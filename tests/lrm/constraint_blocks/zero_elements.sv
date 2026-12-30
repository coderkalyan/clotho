// An array without elements gives no constraint, and x is still randomized.
// The body can never be true for a 2-bit x.
module top;
  class CQueue;
    rand bit [1:0] x;
    int a[$];
    constraint c { foreach (a[i]) x > 3; }
  endclass

  class CDynamic;
    rand bit [1:0] x;
    int a[];
    constraint c { foreach (a[i]) x > 3; }
  endclass

  class CAssociative;
    rand bit [1:0] x;
    int a[int];
    constraint c { foreach (a[i]) x > 3; }
  endclass

  class CString;
    rand bit [1:0] x;
    string a;
    constraint c { foreach (a[i]) x > 3; }
  endclass

  CQueue cq;
  CDynamic cd;
  CAssociative ca;
  CString cs;
  bit [3:0] seen_q, seen_d, seen_a, seen_s;
  int fails_q, fails_d, fails_a, fails_s;

  initial begin
    cq = new;
    cd = new;
    ca = new;
    cs = new;
    repeat (400) begin
      if (cq.randomize() != 1) fails_q++;
      if (cd.randomize() != 1) fails_d++;
      if (ca.randomize() != 1) fails_a++;
      if (cs.randomize() != 1) fails_s++;
      seen_q[cq.x] = 1;
      seen_d[cd.x] = 1;
      seen_a[ca.x] = 1;
      seen_s[cs.x] = 1;
    end
    $display("queue fails=%0d seen=%b", fails_q, seen_q);
    $display("dynamic fails=%0d seen=%b", fails_d, seen_d);
    $display("associative fails=%0d seen=%b", fails_a, seen_a);
    $display("string fails=%0d seen=%b", fails_s, seen_s);
  end
endmodule
