// A change in the top bit of a wide argument is a change.
module top;
  logic [127:0] v;

  initial begin
    $monitor("%h", v);
    v = 128'h0;
    #10 v[127] = 1'b1;
    #10 $finish;
  end
endmodule
