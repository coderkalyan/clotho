// 8.12: a shallow copy copies the cyclic state of randc variables. The copy
// finishes the iteration the original began, and so does the original.
class C;
  randc bit [3:0] c;
endclass

module top;
  C p = new;
  C q;
  bit [15:0] seen, seen_p, seen_q;
  int ok;

  initial begin
    repeat (8) begin
      ok += p.randomize();
      seen[p.c] = 1;
    end
    q = new p;
    seen_p = seen;
    seen_q = seen;
    repeat (8) begin
      ok += q.randomize();
      seen_q[q.c] = 1;
    end
    repeat (8) begin
      ok += p.randomize();
      seen_p[p.c] = 1;
    end
    $display("ok=%0d", ok);
    $display("copy %h", seen_q);
    $display("original %h", seen_p);
  end
endmodule
