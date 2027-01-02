// 10.6.2: a force that no execution reaches is still applied to a mixed variable.
module top;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  initial v[1] = 1'b1;
  initial begin
    $finish;
    force v = 2'b01; // illegal
  end
endmodule
