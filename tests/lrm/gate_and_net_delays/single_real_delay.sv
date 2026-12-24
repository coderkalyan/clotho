// 28.16, 3.14.1: a single real delay, in parentheses (first digit) or not (second digit),
// keeps its fraction in every construct that takes a delay. The two shared nets have an
// undelayed second driver at z beside a delay in parentheses.
module top;
  timeunit 1ns;
  timeprecision 100ps;
  logic a = 0, z = 1'bz;
  wire g1, g2, c1, c2, s1, s2, c3, s3;
  logic v1, v2;
  wire #(1.5) n1;
  wire #1.5 n2;
  wire #(1.5) d1 = a;
  wire #1.5 d2 = a;
  buf #(1.5) b1(g1, a);
  buf #1.5 b2(g2, a);
  cmos #(1.5) m1(c1, a, 1'b1, 1'b0);
  cmos #1.5 m2(c2, a, 1'b1, 1'b0);
  assign #(1.5) s1 = a;
  assign #1.5 s2 = a;
  assign #(1.5) v1 = a;
  assign #1.5 v2 = a;
  assign n1 = a;
  assign n2 = a;
  cmos #(1.5) m3(c3, a, 1'b1, 1'b0);
  assign c3 = z;
  assign #(1.5) s3 = a;
  assign s3 = z;

  task show;
    $display("%.1f buf=%b%b cmos=%b%b assign=%b%b variable=%b%b", $realtime,
             g1, g2, c1, c2, s1, s2, v1, v2);
    $display("%.1f net=%b%b declaration=%b%b shared_cmos=%b shared_assign=%b", $realtime,
             n1, n2, d1, d2, c3, s3);
  endtask

  initial begin
    #100 a = 1;
    #1.4 show;
    #0.2 show;
    $finish;
  end
endmodule
