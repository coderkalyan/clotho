// An array in an inside set stands for its elements (11.4.13). Only the random
// a[1] can be 5.
module array_in_set;
  int a[3] = '{9, 900, 9};
  int ok;

  initial begin
    ok = std::randomize(a[1]) with { 5 inside {a}; };
    $display("ok=%0d a=%0d %0d %0d", ok, a[0], a[1], a[2]);
  end
endmodule
