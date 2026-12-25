// 23.3.2.3, 23.3.2.4: .name and .* connect to a name of the compilation-unit scope, as
// .name(name) does. For .* the name exists, so the default value is not used.
logic [7:0] a = 8'h11;

module top;
  show u1(.a);
  show_default u2(.*);
  initial begin
    #1;
    $display(".name: %h", u1.a);
    $display(".* with a default: %h", u2.a);
  end
endmodule

module show(input logic [7:0] a);
endmodule

module show_default(input logic [7:0] a = 8'hDD);
endmodule
