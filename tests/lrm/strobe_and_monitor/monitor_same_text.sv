// A change of value causes a display even when the formatted text is the same as before.
module top;
  logic [3:0] v;

  initial begin
    $monitor("%h", v);
    v = 4'b00x0;
    #10 v = 4'b00x1;
    #10 $finish;
  end
endmodule
