// $cast between assignment-compatible types converts as an assignment does, in both its forms.
module top;
  int i, j;
  int ok;
  initial begin
    ok = $cast(i, 2.7);
    $display("function %0d %0d", ok, i);
    $cast(j, 2.7);
    $display("task %0d", j);
  end
endmodule
