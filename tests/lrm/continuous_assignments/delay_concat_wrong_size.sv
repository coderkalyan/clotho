// 7.6, 10.10, 10.3.3: an array concatenation of the wrong size for its target is an error
// and assigns nothing, so it schedules no update and leaves a pending one as it was.
module top;
  int q [$];
  int o [2];
  assign #5 o = {q};

  initial begin
    #10 q = '{1, 2};
    #2 q = '{3, 4, 5};
    #2 $display("14 %p", o);
    #2 $display("16 %p", o);
    #10 q = '{6, 7};
    #6 $display("32 %p", o);
    $finish;
  end
endmodule
