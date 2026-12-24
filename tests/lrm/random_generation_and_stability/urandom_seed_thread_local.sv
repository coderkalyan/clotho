// 18.13.1, 18.14.1: $urandom(seed) seeds the RNG of the calling thread only;
// another thread continues its own sequence.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p;
  seq_t   alone, interrupted;
  bit     go, gone;

  initial begin
    wait (go);
    void'($urandom(1));
    gone = 1;
  end

  initial begin
    p = process::self();
    p.srandom(9);
    for (int i = 0; i < 4; i++) alone[i] = $urandom;
    p.srandom(9);
    interrupted[0] = $urandom;
    interrupted[1] = $urandom;
    go = 1;
    wait (gone);
    interrupted[2] = $urandom;
    interrupted[3] = $urandom;
    $display("sequence undisturbed: %b", alone == interrupted);
  end
endmodule
