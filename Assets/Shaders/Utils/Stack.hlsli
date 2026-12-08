#ifndef H_STACK_H
#define H_STACK_H

#ifndef MAX_STACK_SIZE
#error Maximum stack size must be passed in through define
#endif

template <typename T>
struct Stack
{
    uint Ptr;
    T InternalStack[MAX_STACK_SIZE];

    void Push(T i)
    {
        if (Ptr == MAX_STACK_SIZE)
            return;

        InternalStack[Ptr] = i;
        Ptr++;
    }

    T Pop()
    {
        if (Ptr == 0)
            return (T)0;

        Ptr--;
        return InternalStack[Ptr];
    }

    bool IsEmpty()
    {
        return Ptr == 0;
    }
};

template <typename T>
Stack<T> CreateStack()
{
    Stack<T> s;
    s.Ptr = 0;
    return s;
}

#endif