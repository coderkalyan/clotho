// An element that is not an argument is a state variable (18.12.1), even in a
// foreach that also visits argument elements. A state value that breaks the
// constraint makes the call fail and leaves the arguments unchanged (18.6.3).
module foreach_state_element;
  int a[3];
  int ok;

  task automatic try_state(int state_value);
    a = '{900, state_value, 902};
    ok = std::randomize(a[0], a[2]) with {
      foreach (a[i]) a[i] == 10 + i;
    };
    $display("ok=%0d a=%0d %0d %0d", ok, a[0], a[1], a[2]);
  endtask

  initial begin
    try_state(11);
    try_state(50);
  end
endmodule
