// 18.14.3, 18.15: randomize() of an object is independent of every other
// randomization call, $random included.
module top;
  typedef bit [3:0][31:0] seq_t;

  class R;
    rand int x;
  endclass

  R     o;
  seq_t ref_s, s;

  task automatic run(int between, output seq_t s);
    int v;
    o.srandom(5);
    for (int i = 0; i < 4; i++) begin
      void'(o.randomize());
      s[i] = o.x;
      case (between)
        1:       void'($urandom);
        2:       void'($urandom(1));
        3:       void'(std::randomize(v));
        4:       void'($random);
        default: ;
      endcase
    end
  endtask

  initial begin
    o = new;
    run(0, ref_s);
    run(1, s);
    $display("$urandom between: %b", s == ref_s);
    run(2, s);
    $display("$urandom(seed) between: %b", s == ref_s);
    run(3, s);
    $display("std::randomize between: %b", s == ref_s);
    run(4, s);
    $display("$random between: %b", s == ref_s);
  end
endmodule
