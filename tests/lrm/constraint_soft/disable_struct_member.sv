// disable soft can refer to a random member of an unpacked structure. The soft constraint on the
// other member stays (18.5.13.2, 18.4).
module t;
  typedef struct {
    rand bit [1:0] f;
    rand bit [1:0] g;
  } pair_t;

  class C;
    rand pair_t s;
    constraint c { soft s.f == 1; soft s.g == 2; disable soft s.f; }
  endclass

  C c;
  bit failed, wrong_kept;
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
      if (c.s.g != 2) wrong_kept = 1;
    end
    verdict("calls", !failed);
    verdict("member", seen == 4'b1111);
    verdict("other member", !wrong_kept);
  end
endmodule
