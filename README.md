# Multithreaded Restaurant System

A concurrent restaurant simulation written in C using POSIX threads, mutexes, condition variables, semaphores, and shared in-memory queues. The project models customers, waiters, and chefs working simultaneously while coordinating access to limited seating and shared order queues.

## Overview

Each restaurant role runs as one or more threads inside a single process:

- **Customer threads** arrive, wait for an available seat, place an order, wait for their meal, eat, and leave.
- **Waiter threads** seat customers, take orders, and deliver completed meals.
- **Chef threads** retrieve pending orders, simulate food preparation, and place meals into a completed-order queue.

The threads exchange work through bounded circular queues stored in shared memory. Mutexes protect shared state, condition variables allow threads to sleep while queues are empty or full, and a counting semaphore limits the number of customers seated at once.

## Current Simulation Configuration

The current source is configured for a high-load run with:

- 200 customer threads
- 10 available tables
- 5 waiter threads
- 5 chef threads
- Queue capacity of 5 items

These values are defined as constants in the source and can be changed to test different workloads.

## How It Works

1. The main thread initializes the waiting, order, and completed-order queues.
2. Customer threads arrive and wait for a seat controlled by a semaphore.
3. Seated customers enter the waiting queue.
4. Waiter threads remove customers from the waiting queue and place their orders into the order queue.
5. Chef threads consume pending orders, simulate preparation, and add finished meals to the completed queue.
6. Waiter threads retrieve completed meals and signal the correct customer.
7. Each customer waits on a dedicated condition variable until their meal is delivered.
8. After eating, the customer releases the seat for another customer.
9. Once service is complete, the program closes the restaurant, wakes blocked worker threads, joins them, and releases synchronization resources.

## Concurrency Architecture

```text
 Customer Threads
        |
        | seat semaphore
        v
+-------------------+
|   Waiting Queue   | -- consumed by --> Waiter Threads
+-------------------+                         |
                                              v
                                      +---------------+
                                      |  Order Queue  |
                                      +---------------+
                                              |
                                              v
                                         Chef Threads
                                              |
                                              v
                                    +-----------------+
                                    | Completed Queue |
                                    +-----------------+
                                              |
                                              v
                                      Waiter delivery
                                              |
                                              v
                              Per-customer condition signal
```

## Synchronization Design

### Bounded queues

The waiting, order, and completed queues are circular buffers. Each queue contains:

- A mutex for exclusive access
- A `not_empty` condition variable for consumers
- A `not_full` condition variable for producers
- Front, rear, and item-count fields

Producers block when a queue is full, while consumers block when it is empty. This avoids busy waiting and demonstrates the producer-consumer pattern.

### Seating semaphore

A named POSIX semaphore tracks available tables. Customers must acquire the semaphore before being seated and release it when they leave. The named-semaphore approach also supports macOS, where unnamed process-shared semaphore support is limited.

### Customer meal delivery

Each customer has a mutex, a meal-ready condition variable, and an order-status flag. A waiter signals the appropriate customer after retrieving that customer's completed meal.

### Coordinated shutdown

A shared restaurant-status flag allows worker threads to distinguish an empty queue from a closed restaurant. During shutdown, blocked threads are signaled so they can exit instead of waiting indefinitely.

## Operating-System Concepts Demonstrated

- Thread creation and lifecycle management with `pthread_create()` and `pthread_join()`
- Mutual exclusion with `pthread_mutex_t`
- Condition synchronization with `pthread_cond_t`
- Counting semaphores with `sem_open()`, `sem_wait()`, and `sem_post()`
- Producer-consumer queues
- Shared-memory coordination between threads
- Race-condition and deadlock prevention
- Graceful worker shutdown
- Timestamped event logging with `gettimeofday()`

## Build and Run

### Requirements

- A POSIX-compatible operating system such as Linux or macOS
- GCC or Clang
- POSIX threads and semaphore support

### Compile

From the repository root:

```bash
cc -std=c11 -Wall -Wextra -pthread *.c -o restaurant
```

### Run

```bash
./restaurant
```

The terminal output records customer arrivals, seating, order placement, food preparation, meal delivery, departures, and restaurant shutdown.

## Testing

Useful configurations include:

- Fewer customers than tables to verify basic execution
- More customers than tables to test semaphore-controlled waiting
- Multiple waiters and chefs to expose race conditions
- Small queue capacities to force `not_full` and `not_empty` waits
- High customer counts to stress shutdown and scheduling behavior

## Known Limitation

During development, some high-load thread schedules could leave a small number of customers or worker threads waiting near the end of the simulation. The restaurant-status flag and shutdown broadcasts reduce this problem, but the termination path would benefit from additional stress testing and stricter accounting of queued, active, and completed customers.

## Possible Future Improvements

- Accept customer, table, waiter, chef, and queue counts as command-line arguments
- Separate queue and simulation logic into reusable source and header files
- Add complete error handling for all thread and semaphore operations
- Track throughput, average wait time, and total service time
- Replace global shutdown state with explicit sentinel work items or a structured lifecycle controller
- Add repeatable stress tests and ThreadSanitizer checks
- Save event logs to a file for later analysis

## Coursework Attribution

This project was originally developed for **CIS 3207 at Temple University** during Fall 2025. The restaurant-simulation concept and project requirements were provided through the course; the multithreaded C implementation and portfolio documentation in this repository represent my work.

The repository is shared as a portfolio example of operating-systems and concurrent-programming concepts. Students completing similar coursework should follow their institution's academic-integrity policies and should not submit this implementation as their own.
