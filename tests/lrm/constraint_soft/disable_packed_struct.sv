// A packed structure is one random variable. disable soft on it discards the soft constraints in which
// any of its members appears (18.5.13.2, 18.4; ruling: question 3 of soft-details).
module t;
  typedef struct packed {
    bit [1:0] f;
    bit [1:0] g;
  } pair_t;

  class C;
    rand pair_t s;
    rand bit [1:0] y, z;
    constraint c {
      soft s.f == 1;
      soft y == s.g;
      soft z == 2;
      disable soft s;
    }
  endclass

  C c;
  bit failed, wrong_kept, differs;
  bit [3:0] seen;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.s.f] = 1;
      if (c.y != c.s.g) differs = 1;
      if (c.z != 2) wrong_kept = 1;
    end
    verdict("calls", !failed);
    verdict("first member", seen == 4'b1111);
    verdict("second member", differs);
    verdict("other variable", !wrong_kept);
  end
endmodule
