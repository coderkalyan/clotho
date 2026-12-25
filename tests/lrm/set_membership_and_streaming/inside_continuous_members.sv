// 10.3.2 with 11.4.13: values, bounds and arrays in the set are operands, so a change in any re-evaluates.
module top;
  int a = 5;
  int m = 0;
  int lo = 1;
  int hi = 2;
  int arr [2] = '{9, 9};
  wire r;
  assign r = a inside {m, [lo:hi], arr};
  initial begin
    #1 $display("start %b", r);
    hi = 7;
    #1 $display("high bound %b", r);
    lo = 6;
    #1 $display("low bound %b", r);
    arr[1] = 5;
    #1 $display("element in %b", r);
    arr[1] = 9;
    #1 $display("element out %b", r);
    m = 5;
    #1 $display("value %b", r);
  end
endmodule
