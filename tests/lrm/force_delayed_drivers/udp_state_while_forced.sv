// A latch primitive drives a variable. Forcing the variable does not change the
// state of the primitive, so a "no change" row keeps the state it had before.
primitive latch(q, ena_, data);
  output q; reg q;
  input ena_, data;
  table
    // ena_ data : q : q+
       0    1    : ? : 1 ;
       0    0    : ? : 0 ;
       1    ?    : ? : - ;
  endtable
endprimitive

module top;
  logic ena_, data, y;
  latch g(y, ena_, data);
  initial begin
    ena_ = 0;
    data = 1;
    #10 ena_ = 1;
    #10 force y = 0;
    #10 data = 0;
    #1  $display("forced y=%b", y);
    #9  release y;
    #1  $display("released y=%b", y);
    $finish;
  end
endmodule
