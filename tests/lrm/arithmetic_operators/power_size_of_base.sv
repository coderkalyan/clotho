// 11.6.1, 11.6.3: a self-determined power has the size of its base; in an
// assignment the base takes the size of the left-hand side.
module test;
  logic [3:0]  a = 4'hf;
  logic [5:0]  b = 6'ha;
  logic [15:0] c;
  initial begin
    $display("self-determined: %b", a ** b);
    c = {a ** b};
    $display("in a concatenation: %h", c);
    c = a ** b;
    $display("in an assignment: %h", c);
  end
endmodule
