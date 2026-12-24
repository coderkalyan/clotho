// 18.4: a randc packed structure is one integral variable, so the whole vector
// cycles rather than each member.
typedef struct packed {
  bit [1:0] hi;
  bit [1:0] lo;
} pair_t;

class C;
  randc pair_t s;
endclass

module top;
  C p = new;
  bit [15:0] seen;
  int ok;

  initial begin
    repeat (16) begin
      ok += p.randomize();
      seen[p.s] = 1;
    end
    $display("ok=%0d seen=%h", ok, seen);
  end
endmodule
