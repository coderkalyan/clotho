// 10.8, 10.7: in every assignment-like context the target gives its size to
// the expression, so each of these keeps the carry of a 4-bit sum.
module pass (input logic [7:0] p, output logic [7:0] q);
  assign q = p;
endmodule

module test;
  logic [3:0] a = 4'd15, b = 4'd1;
  logic [7:0] nonblocking, ported;
  wire  [7:0] continuous;
  assign continuous = a + b;
  pass u (.p(a + b), .q(ported));
  function automatic logic [7:0] argument(input logic [7:0] v);
    return v;
  endfunction
  function automatic logic [7:0] returned();
    return a + b;
  endfunction
  initial begin
    nonblocking <= a + b;
    #1;
    $display("nonblocking %h", nonblocking);
    $display("continuous %h", continuous);
    $display("port %h", ported);
    $display("argument %h", argument(a + b));
    $display("return %h", returned());
    $display("type cast %h", byte'(a + b));
  end
endmodule
