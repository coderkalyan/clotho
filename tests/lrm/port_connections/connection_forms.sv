// 23.3.3.3, 23.3.3.8: an input net can be connected to any expression, and every
// instance of a module has connections of its own.
module child(input [7:0] i, output [7:0] o);
  assign o = i + 8'h01;
endmodule

module top;
  logic [7:0] s;
  wire [7:0] plain, expression, empty, narrow;
  logic [7:0] constant;
  child c0(s, plain);
  child c1(s ^ 8'hf0, expression);
  child c2(.i(), .o(empty));
  child c3(8'd7, constant);
  child c4(s[3:0], narrow);

  task show;
    $display("s=%h plain %h", s, plain);
    $display("s=%h expression %h", s, expression);
    $display("s=%h empty %h", s, empty);
    $display("s=%h constant to a variable %h", s, constant);
    $display("s=%h part-select %h", s, narrow);
  endtask

  initial begin
    s = 8'h12;
    #1 show;
    s = 8'hff;
    #1 show;
  end
endmodule
