// 11.4.13: values, do-not-cares and ranges cover every bit of operands wider than a machine word.
module top;
  logic [99:0] v = 100'h1_23456789_abcdef01_23456789;
  logic [99:0] member = 100'h9_23456789_abcdef01_23456789;
  logic [99:0] low = {36'h1, 64'hffff_ffff_ffff_ffff};
  logic [99:0] high = {36'h2, 64'h1};
  initial begin
    $display("differs in bit 99: %b", v inside {member});
    member[99] = 1'bx;
    $display("x in bit 99: %b", v inside {member});
    v = {36'h2, 64'h0};
    $display("within range: %b", v inside {[low:high]});
    v = {36'h3, 64'h0};
    $display("above range: %b", v inside {[low:high]});
  end
endmodule
