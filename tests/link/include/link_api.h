#ifndef DDC_LINK_API_H
#define DDC_LINK_API_H

extern int shared_value;
extern int *shared_pointer;
int first_step(int value);
int second_step(int value);
int *first_private_address(void);
int *second_private_address(void);
extern int size;
int add(int value);

#endif
