// 28.14, Table 28-8, driving strengths. The first three lines: supply, strong, pull and weak
// through one kind of switch. The last: strong 0 through two rnmos in series, against
// strong 1 through two rpmos in series.
module top;
  wire (supply1, supply0) su = 1'b1;
  wire (strong1, strong0) st = 1'b1;
  wire (pull1, pull0) pu = 1'b1;
  wire (weak1, weak0) we = 1'b1;
  wire lo = 1'b0;
  wire nsu, nst, npu, nwe;
  wire psu, pst, ppu, pwe;
  wire csu, cst, cpu, cwe;
  wire a, b, w;
  rnmos n1 (nsu, su, 1'b1);
  rnmos n2 (nst, st, 1'b1);
  rnmos n3 (npu, pu, 1'b1);
  rnmos n4 (nwe, we, 1'b1);
  rpmos p1 (psu, su, 1'b0);
  rpmos p2 (pst, st, 1'b0);
  rpmos p3 (ppu, pu, 1'b0);
  rpmos p4 (pwe, we, 1'b0);
  rcmos c1 (csu, su, 1'b1, 1'b0);
  rcmos c2 (cst, st, 1'b1, 1'b0);
  rcmos c3 (cpu, pu, 1'b1, 1'b0);
  rcmos c4 (cwe, we, 1'b1, 1'b0);
  rnmos s1 (a, lo, 1'b1);
  rnmos s2 (w, a, 1'b1);
  rpmos s3 (b, st, 1'b0);
  rpmos s4 (w, b, 1'b0);
  initial begin
    #1;
    $display("rnmos %v %v %v %v", nsu, nst, npu, nwe);
    $display("rpmos %v %v %v %v", psu, pst, ppu, pwe);
    $display("rcmos %v %v %v %v", csu, cst, cpu, cwe);
    $display("two in series %v", w);
  end
endmodule
