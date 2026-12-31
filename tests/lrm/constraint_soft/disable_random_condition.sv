// disable soft under a random condition discards the soft constraint only in the solutions in which
// the condition is true. All solutions are equally likely (18.5.13.2, 18.5.12, 18.5.9; ruling:
// question 1 of soft-details and of disable-soft).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint a { soft x == 1; }
    constraint b { if (g) disable soft x; }
  endclass

  C c;
  bit failed;
  bit [3:0] seen_0, seen_1;
  int zeros;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // The solutions (g, x) are (0, 1), (1, 0), (1, 1), (1, 2) and (1, 3).
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.g) seen_1[c.x] = 1;
      else begin
        seen_0[c.x] = 1;
        zeros++;
      end
    end
    verdict("calls", !failed);
    verdict("condition false", seen_0 == 4'b0010);
    verdict("condition true", seen_1 == 4'b1111);
    verdict("uniform", near(zeros, 800));
  end
endmodule
