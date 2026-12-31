// With the argument arr[0].b, arr[i].b is random only for i == 0, and every
// arr[i].a is a state variable.
module struct_member;
  typedef struct {
    int a;
    int b;
  } pair_t;

  pair_t arr[2];
  int ok;

  task automatic try_state(int state_value);
    arr[0].a = 5;
    arr[0].b = 900;
    arr[1].a = 7;
    arr[1].b = state_value;
    ok = std::randomize(arr[0].b) with {
      foreach (arr[i]) arr[i].b == arr[i].a + 1;
    };
    $display("ok=%0d arr=%0d,%0d %0d,%0d", ok,
             arr[0].a, arr[0].b, arr[1].a, arr[1].b);
  endtask

  initial begin
    try_state(8);
    try_state(50);
  end
endmodule
