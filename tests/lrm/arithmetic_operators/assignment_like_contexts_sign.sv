// 10.8, 10.7, 23.3.3.8, 11.8.4: in every assignment-like context the source is
// extended by its own sign: a 4-bit signed -1 gives ff, an unsigned 15 gives 0f.
// An output port does so into a net, a variable and a concatenation, and copies
// a sign bit of x.
module sink (input logic [7:0] p, output logic [7:0] q);
  assign q = p;
endmodule

module source (output logic signed [3:0] s,
               output logic        [3:0] u,
               output logic signed [3:0] m2,
               output logic signed [3:0] m3,
               output logic signed [3:0] sx);
  assign s = -4'sd1;
  assign u = 4'd15;
  assign m2 = -4'sd2;
  assign m3 = -4'sd3;
  assign sx = 4'bxx01;
endmodule

module test;
  logic signed [3:0] m1 = -4'sd1;
  logic [7:0] nonblocking, ported, outarg, variable;
  logic [1:0] hi;
  logic [5:0] lo;
  wire  [7:0] continuous, from_signed, from_x;
  wire signed [7:0] from_unsigned;
  assign continuous = m1;
  sink   u_sink (.p(m1), .q(ported));
  source u_source (.s(from_signed), .u(from_unsigned), .m2(variable),
                   .m3({hi, lo}), .sx(from_x));
  function automatic logic [7:0] argument(input logic [7:0] v);
    return v;
  endfunction
  function automatic logic [7:0] returned();
    return m1;
  endfunction
  task automatic give(output logic signed [3:0] v);
    v = -4'sd1;
  endtask
  initial begin
    nonblocking <= m1;
    #1;
    give(outarg);
    $display("nonblocking %h", nonblocking);
    $display("continuous %h", continuous);
    $display("input port %h", ported);
    $display("signed output port %h", from_signed);
    $display("unsigned output port %h", from_unsigned);
    $display("output port to a variable %b", variable);
    $display("output port to a concatenation %b %b", hi, lo);
    $display("output port with x %b", from_x);
    $display("input argument %h", argument(m1));
    $display("output argument %h", outarg);
    $display("return %h", returned());
    $display("type cast %h", byte'(m1));
  end
endmodule
