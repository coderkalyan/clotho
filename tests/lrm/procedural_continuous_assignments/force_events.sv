// 10.6.2, 9.4.2: a force that changes the value is an event. A write or a driver change
// that it hides is not. A release is an event only if the value changes.
module top;
  logic v = 1'b0;
  logic a = 1'b0;
  wire w;

  assign w = a;

  // The first change of w, from z, is at time 0 and is not observed.
  always @(v) $display("  v changed to %b", v);
  always @(posedge w) if ($time > 0) $display("  w rose");
  always @(negedge w) if ($time > 0) $display("  w fell");

  initial begin
    #1 $display("force variable");
    force v = 1'b1;
    #1 $display("write variable while forced");
    v = 1'b0;
    #1 $display("release variable");
    release v;
    #1 $display("write variable");
    v = 1'b0;
    #1 $display("force net");
    force w = 1'b1;
    #1 $display("change driver while forced");
    a = 1'b1;
    #1 a = 1'b0;
    #1 a = 1'b1;
    #1 a = 1'b0;
    #1 $display("release net");
    release w;
    #1 $display("end");
  end
endmodule
