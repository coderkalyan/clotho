// In disable soft p[1].f both the index and the member count: only one of four soft constraints is
// discarded (18.5.13.2, 18.4).
module t;
  typedef struct {
    rand bit [1:0] f;
    rand bit [1:0] g;
  } pair_t;

  class C;
    rand pair_t p[2];
    constraint c {
      foreach (p[i]) {
        soft p[i].f == 1;
        soft p[i].g == 2;
      }
      disable soft p[1].f;
    }
  endclass

  C c;
  bit failed, wrong_index, wrong_member;
  bit [3:0] seen;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.p[1].f] = 1;
      if (c.p[0].f != 1) wrong_index = 1;
      if (c.p[0].g != 2 || c.p[1].g != 2) wrong_member = 1;
    end
    verdict("calls", !failed);
    verdict("p[1].f", seen == 4'b1111);
    verdict("p[0].f", !wrong_index);
    verdict("member g", !wrong_member);
  end
endmodule
