#include <stdio.h>
#include <stdlib.h>       
#include <pthread.h>      
#include <semaphore.h>    
#include <unistd.h>       
#include <stdbool.h>      
#include <time.h>         
#include <string.h>   
#include <sys/time.h>
#include <fcntl.h>


// defining things for the program -> want the number of customers, waiers, the size of the queue, and tables
#define CUSTOMERS 200
#define NUM_TABLES 10     
#define WAITERS 5               
#define NUM_CHEFS 5          
#define WAITING_CAPACITY 5


// structures for the customers, order, and queue
// for the customer 
// want who, is the order ready, check if the meal is ready 
typedef struct{
    int id; // customer id 
    bool order_ready; // bool for the order status i.e ready or not 
    pthread_cond_t meal_ready; // condition variable for when the meal is ready -> need to get info from 
    pthread_mutex_t mutex; // lock for the shared data
} Customer; 

// order object, used to keep track of which customer placed which order
typedef struct {
    int customer_id; // need to give correct orders 
} Order;

// queue structure, used for the waiting queue, order queue, and completed order queue
typedef struct {
    Order items[WAITING_CAPACITY]; // array of orders, same size as the waiting capacity
    int front, rear, count; // keep tract of the queue and dequeue i.e the index of the next item to dequeue, the last item, and the count
    pthread_mutex_t mutex; // lock only allowing 1 thread to acccess the queue
    pthread_cond_t not_empty; // condition variable to see if it's not empty
    pthread_cond_t not_full; // condition variable to see if it's not full 
} Queue;

// global variables for the semaphores and queues -> all global so all threads can access them
sem_t *seats; // semaphore for the number of available seats in the restaurant
Queue waiting_queue;     // global customer queue
Queue order_queue;       // global order queue
Queue completed_queue;   // global completed order queue
Customer *customers[CUSTOMERS]; // array of customer pointers, keep track of them globally -> needed for signaling when their meal is ready
pthread_mutex_t customer_lock; // mutex to protect access to the customers array -> needed for signaling customers when their meal is ready
bool restaurant_open = true; // flag to indicate if the restaurant is open, used to stop threads when closing, added to avoid deadlocks, another way to signal threads to exit when restaurant is closed

// copied the event log from the last project 
// activity log for restaurant -> simple function to log activities, keep track of orders 
void log_event(const char *activity){
    // want to log activity and time implement file logging later
    struct timeval timeValue; // struct to hold the time 
    gettimeofday(&timeValue, NULL); // get the current time
    long milliseconds = timeValue.tv_usec / 1000; // get milliseconds
    struct tm *tm_info = localtime(&timeValue.tv_sec); // convert to local time
    printf("[%02d.%03ld] %s\n", tm_info->tm_sec, milliseconds, activity);; // print the activity with timestamp to, need to format the time properly not unix time
}

// queue functions
// create and initialize the queue, want it to be circular
// the queue 
void queue_init(Queue* q){
    q->front = 0; // initialize front index 
    q->rear = 0; // initialize rear index
    q->count = 0; // initialize count 
    pthread_mutex_init(&q->mutex, NULL); // initialize the mutex
    pthread_cond_init(&q->not_empty, NULL); // initialize the not empty condition variable, sleeps when empty -> avoids busy waiting
    pthread_cond_init(&q->not_full, NULL); // initialize the not full condition variable, sleeps when full -> avoids busy waiting
}

// enqueue function
// add an item to the rear of the queue, wait if full, signal not empty when done and unlock
void enqueue(Queue* q, Order item){
    pthread_mutex_lock(&q->mutex); // lock the queue so only 1 thread can access it

    // wait until the queue is not full, only proceed when there is space
    while(q->count == WAITING_CAPACITY){
        pthread_cond_wait(&q->not_full, &q->mutex);
    }

    // add the item to the rear of the queue
    q->items[q->rear] = item;
    q->rear = (q->rear + 1) % WAITING_CAPACITY; // circular increment, % waiting capacity to wrap around  
    q->count++;  // increment the count

    // signal that the queue is not empty
    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->mutex); // unlock the queue
}

// dequeue function
// remove an item from the front of the queue, wait if empty, signal not full when done and unlock
Order dequeue(Queue* q){
    pthread_mutex_lock(&q->mutex); // lock the queue so only 1 thread can access it

    // wait until the queue is not empty
    while(q->count == 0 && restaurant_open){
        pthread_cond_wait(&q->not_empty, &q->mutex);
    }

    // check if the restaurant is closed and the queue is empty
    if(q->count == 0 && !restaurant_open){
        pthread_mutex_unlock(&q->mutex); // unlock the queue
        return (Order){.customer_id = -1}; // return an invalid order to indicate the restaurant is closed
    }

    // remove the item from the front of the queue
    Order item = q->items[q->front];
    q->front = (q->front + 1) % WAITING_CAPACITY; // circular increment
    q->count--;

    // signal that the queue is not full
    pthread_cond_signal(&q->not_full);
    pthread_mutex_unlock(&q->mutex); // unlock the queue

    return item; // return the dequeued item
}

/// waiter thread 
void *waiter_thread(void *arg){
    // seat guests, take orders, serve meals 
    int waiter_id = *((int*)arg); // get the waiter id from the argument 
    
    // main loop for the waiter thread -> keep running while the restaurant is open or there are customers/orders to process
    while(restaurant_open || waiting_queue.count > 0 || completed_queue.count > 0){

        // seat guests -> dequeue customers from the waiting queue
        Order next_customer = dequeue(&waiting_queue); // dequeue the next customer from the waiting queue -> seat them
        if (next_customer.customer_id == -1) break; // check if the restaurant is closed and if there are no more customers, so we can exit the loop and avoid deadlock

        printf("Waiter %d seated Customer %d\n", waiter_id, next_customer.customer_id); // say the customer was seated 
        log_event("Customer seated \n"); // log the event

        // take orders -> push order to the order queue
        Order order; 
        order.customer_id = next_customer.customer_id; // set the order customer id in the order object
        enqueue(&order_queue, order); // add the order to the order queue
        printf("Waiter %d took order from Customer %d\n", waiter_id, order.customer_id); // say the order was taken
        log_event("Order taken \n"); // log the event

        // serve meals -> check if a completed order is ready, notify the customer using condition variable
        Order completed_order = dequeue(&completed_queue); // dequeue the completed order from the completed order queue
        if (completed_order.customer_id == -1) continue; // if restaurant closed or no completed orders, continue loop
        
        // get the customer object from the global customer array
        pthread_mutex_lock(&customer_lock); // lock the customer array to access the customer object
        Customer* customer = customers[completed_order.customer_id - 1]; // get the customer object from the global customer array
        pthread_mutex_unlock(&customer_lock); // unlock the customer array

        if(customer != NULL){ // check if the customer object is valid -> avoid segmentation fault and race conditions
            pthread_mutex_lock(&customer->mutex); // lock the customer mutex
            customer->order_ready = true; // set the order ready flag to true -> signal the customer
            pthread_cond_signal(&customer->meal_ready); // signal the customer that their meal is ready -> lets them proceed 
            pthread_mutex_unlock(&customer->mutex); // unlock the customer mutex 

            printf("Waiter %d served meal to Customer %d \n", waiter_id, completed_order.customer_id); // say the meal was served
            log_event("Meal served \n"); // log the event
        }
    }
    return NULL;
}

// customer thread
void *customer_thread(void *arg){
    // arrive at the restaurant, wait to be seated, place order, wait for meal, eat meal, leave restaurant
    // create a new customer object

    // initialize all the values
    int customer_id = *((int*)arg); // get the customer id from the argument
    Customer* customer = malloc(sizeof(Customer)); // allocate memory for the customer object
    customer->id = customer_id; // assign the customer id
    customer->order_ready = false; // initially the order is not ready
    pthread_mutex_init(&customer->mutex, NULL); // initialize the mutex
    pthread_cond_init(&customer->meal_ready, NULL); // initialize the condition variable

    // add the customer to the global customer array -> need for signaling later
    pthread_mutex_lock(&customer_lock); // lock the customer array to add the customer
    customers[customer->id - 1] = customer; // add the customer to the global customer array for easy access later, -1 for 0 indexing
    pthread_mutex_unlock(&customer_lock); // unlock the customer array so other threads can access it

    // arrive at the restaurant -> wait for available seat before entering waiting queue
    sleep(rand() % 3 + 1); // sleep for a random amount of time between 1 and 3 seconds to simulate arrival time
    printf("Customer %d arrived at the restaurant \n", customer->id); // say the customer arrived
    log_event("Customer arrived \n"); // log the event

    // wait for a seat to become available -> prevents overfilling
    sem_wait(seats); // wait for an available seat in the restaurant before entering queue
    //printf("Customer %d found a seat\n", customer->id); // say seat was found
    log_event("Seat acquired"); // log the event

    // enter the waiting queue once seat is available
    enqueue(&waiting_queue, (Order){.customer_id = customer->id}); // enqueue the customer to the waiting queue
    //printf("Customer %d entered waiting queue\n", customer->id);
    log_event("Customer enqueued"); // log the event

    // wait to be seated -> waiter will dequeue and seat them
    printf("Customer %d is being seated\n", customer->id); // say the customer is being seated
    log_event("Customer seated \n"); // log the event

    // place order -> eat meal -> wait for the meal to be ready using condition variable
    srand(time(NULL) ^ (customer_id + 916313416)); // seed the random number generator with my tuID for eating time 

    // create the menu 
    const char *menu_items[] = {"Pizza", "Burger", "Pasta"};
    int num_items = 3;

    // choose a random item from the menu
    const char *chosen_item = menu_items[rand() % num_items];
    printf("Customer %d placed order for %s\n", customer->id, chosen_item); // say the order was placed
    log_event("Order placed \n"); // log the event

    // wait for meal to be ready -> wait on the condition variable
    pthread_mutex_lock(&customer->mutex); // lock the customer mutex
    while(!customer->order_ready){
        pthread_cond_wait(&customer->meal_ready, &customer->mutex); // wait for the meal to be ready
    }
    pthread_mutex_unlock(&customer->mutex); // unlock the customer mutex

    // the meal is ready
    printf("Customer %d's meal is ready\n", customer->id); // say the meal is ready
    log_event("Meal ready \n"); // log the event

    // eat meal -> wait a random amount of time to simulate eating
    sleep(rand() % 3 + 1); // sleep for a random amount of time between 1 and 3 seconds to simulate eating

    // leave restaurant -> free seat and clean up memory
    printf("Customer %d is leaving the restaurant\n", customer->id); // say the customer is leaving
    log_event("Customer leaving \n"); // log the event

    // clean up -> customer is done, free up seat and memory
    sem_post(seats); // free up the seat in the restaurant
    pthread_mutex_destroy(&customer->mutex); // destroy the mutex
    pthread_mutex_lock(&customer_lock); // lock the customer array to remove the customer
    customers[customer->id - 1] = NULL; // remove the customer from the global customer array
    pthread_cond_destroy(&customer->meal_ready); // destroy the condition variable
    pthread_mutex_unlock(&customer_lock); // unlock after removing the customer
    free(customer); // free the customer object memory

    return NULL;
}


// chef thread 
void *chef_thread(void *arg){
    // prepare meals, notify waiters when meals are ready
    int chef_id = *((int*)arg); // get the chef id from the argument
    srand(time(NULL) ^ (chef_id + 916313416)); // seed the random number generator with my tuID for delay time 
    while(1){
        // dequeue order -> get the next order from the order queue, want to remove it from the queue
        Order order = dequeue(&order_queue); // dequeue the next order from the order queue
        if (order.customer_id == -1) break; // check if the restaurant is closed andd if there are no more customers 
        printf("Chef received order for Customer %d\n", order.customer_id); // say the order was received
        log_event("Order received \n"); // log the event

        // prepare meal -> wait a random amount of time to simulate meal prep
        //sleep(rand() % 5 + 1); // sleep for a random amount of time between 1 and 5 seconds
        sleep(2);

        // notify waiters -> signal the waiter that the meal is ready -> push to the completed order queue
        enqueue(&completed_queue, order); // enqueue the completed order to the completed order queue
        printf("Chef prepared meal for Customer %d\n", order.customer_id); // say the meal was prepared
        log_event("Meal prepared \n"); // log the event

    }
    return NULL;
}


int main(void){
    srand((unsigned int)time(NULL) + 916313416); // seed the random number generator with my tuID for delay time 

    // main function to initialize semaphores, create threads, and start the simulation
   
    // initialize semaphores, queues and locks
    seats = sem_open("/restaurant_seats", O_CREAT, 0644, NUM_TABLES); // had to change to sem_open to work properly with pthread 
    if (seats == SEM_FAILED) {
        perror("sem_open failed");
        exit(EXIT_FAILURE);
    }
    queue_init(&waiting_queue);
    queue_init(&order_queue);
    queue_init(&completed_queue);
    pthread_mutex_init(&customer_lock, NULL);
   
    // initialize the global customer array to NULL
    for(int i = 0; i < CUSTOMERS; i++){
        customers[i] = NULL;
    }


    // create threads 
    // create arrays for the threads and their ids
    pthread_t waiters[WAITERS];
    pthread_t chefs[NUM_CHEFS]; 
    pthread_t customers_threads[CUSTOMERS];
    int waiter_ids[WAITERS];
    int chef_ids[NUM_CHEFS];
    int customer_ids[CUSTOMERS];

    // for loops to create all the threads 
    // create waiter threads
    for (int i = 0; i < WAITERS; i++) {
        waiter_ids[i] = i + 1; // need unique id for each waiter to pass to the function 
        pthread_create(&waiters[i], NULL, waiter_thread, &waiter_ids[i]);
    }

    // create chef threads
    for (int i = 0; i < NUM_CHEFS; i++) { 
        chef_ids[i] = i + 1; 
        pthread_create(&chefs[i], NULL, chef_thread, &chef_ids[i]);
    }

    // create customer threads
    for(int i = 0; i < CUSTOMERS; i++){
        customer_ids[i] = i + 1;
        pthread_create(&customers_threads[i], NULL, customer_thread, &customer_ids[i]);
    }

    // join customer threads -> wait for all customers to finish then exit
     for (int i = 0; i < CUSTOMERS; i++) {
        pthread_join(customers_threads[i], NULL);
    }

    // close the restaurant -> set the flag to false and wake up all threads waiting on the queues
    pthread_mutex_lock(&waiting_queue.mutex);
    pthread_mutex_lock(&order_queue.mutex);
    pthread_mutex_lock(&completed_queue.mutex);

    restaurant_open = false; // once all customers are done, close the restaurant -> singal to all threads to exit and end chef and waiter threads

    // wake up all threads stuck in dequeue -> broadcast to all waiting threads 
    pthread_cond_broadcast(&waiting_queue.not_empty);
    pthread_cond_broadcast(&order_queue.not_empty);
    pthread_cond_broadcast(&completed_queue.not_empty);

    // release any waiters stuck waiting for seats
    for (int i = 0; i < WAITERS; i++) {
        sem_post(seats); // release a seat for each waiter
    }

    // unlock the mutexes -> done with the queues 
    pthread_mutex_unlock(&waiting_queue.mutex);
    pthread_mutex_unlock(&order_queue.mutex);
    pthread_mutex_unlock(&completed_queue.mutex);   

    // join waiter and chef threads to clean up
    for (int i = 0; i < WAITERS; i++) {
        pthread_join(waiters[i], NULL);
    }

    // join chef threads 
    for (int i = 0; i < NUM_CHEFS; i++) {
        pthread_join(chefs[i], NULL);
    }

    printf("All customers have been served. Closing restaurant.\n");
    log_event("Restaurant closed");

    // clean up semaphores 
    sem_close(seats); // changed to sem_close to match sem_open
    sem_unlink("/restaurant_seats");
    return 0;
}
