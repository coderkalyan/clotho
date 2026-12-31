// a.sum() is an expression over each element (18.5.7.2), so it includes the
// random a[0] as well as the state variables a[1] and a[2].
module array_sum;
  int a[3] = '{900, 12, 8};
  int ok;

  initial begin
    ok = std::randomize(a[0]) with { a.sum() == 50; };
    $display("ok=%0d a=%0d %0d %0d", ok, a[0], a[1], a[2]);
  end
endmodule
