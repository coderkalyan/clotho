// 23.3.2.3, 23.3.2.4, 23.4: in a nested module, .name and .* connect to the names of the
// module around it. For .* the name exists, so the default value is not used.
module top;
  logic [7:0] a = 8'h11;
  module inner;
    show u1(.a);
    show_default u2(.*);
  endmodule
  inner i();
  initial begin
    #1;
    $display(".name: %h", i.u1.a);
    $display(".* with a default: %h", i.u2.a);
  end
endmodule

module show(input logic [7:0] a);
endmodule

module show_default(input logic [7:0] a = 8'hDD);
endmodule
