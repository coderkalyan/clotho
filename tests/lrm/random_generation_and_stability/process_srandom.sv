// 18.13.3, 18.14.1: seeding a process determines every randomization call it
// then makes, whatever it drew before.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p;
  seq_t   a [3], b [3];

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
    p = process::self();
    for (int kind = 0; kind < 3; kind++) begin
      p.srandom(5);
      a[kind] = draw(kind);
    end
    for (int kind = 0; kind < 3; kind++) begin
      p.srandom(5);
      b[kind] = draw(kind);
    end
    $display("$urandom repeats: %b", a[0] == b[0]);
    $display("$urandom_range repeats: %b", a[1] == b[1]);
    $display("std::randomize repeats: %b", a[2] == b[2]);
  end
endmodule
