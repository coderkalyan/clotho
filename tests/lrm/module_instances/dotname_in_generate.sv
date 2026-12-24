// 23.3.2.3, 23.3.2.4: in a generate block, .name and .* reach the signals of the
// enclosing module. For .* the name exists, so the default value is not used.
module top;
  logic [7:0] a = 8'h11;
  if (1) begin : g
    show u1(.a);
    show u2(.*);
    show_default u3(.*);
  end
  initial begin
    #1;
    $display(".name: %h", g.u1.a);
    $display(".*: %h", g.u2.a);
    $display(".* with a default: %h", g.u3.a);
  end
endmodule

module show(input logic [7:0] a);
endmodule

module show_default(input logic [7:0] a = 8'hDD);
endmodule
