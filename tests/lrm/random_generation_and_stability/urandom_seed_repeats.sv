// 18.13.1, 18.14.1: $urandom(seed) starts the sequence that belongs to the
// seed. The calls that follow in the thread repeat too, of whatever kind,
// because a thread has one RNG for all of them.
module top;
  typedef bit [3:0][31:0] seq_t;
  int unsigned first_a, first_b;
  seq_t        a [3], b [3];

  function automatic seq_t draw(int kind);
    seq_t s;
    int   v;
    for (int i = 0; i < 4; i++) begin
      case (kind)
        0:       v = $urandom;
        1:       v = $urandom_range(1_000_000_000);
        default: void'(std::randomize(v));
      endcase
      s[i] = v;
    end
    return s;
  endfunction

  initial begin
    for (int kind = 0; kind < 3; kind++) begin
      first_a = $urandom(254);
      a[kind] = draw(kind);
    end
    for (int kind = 0; kind < 3; kind++) begin
      first_b = $urandom(254);
      b[kind] = draw(kind);
    end
    $display("value of the seeding call: %b", first_a == first_b);
    $display("$urandom after it: %b", a[0] == b[0]);
    $display("$urandom_range after it: %b", a[1] == b[1]);
    $display("std::randomize after it: %b", a[2] == b[2]);
  end
endmodule
