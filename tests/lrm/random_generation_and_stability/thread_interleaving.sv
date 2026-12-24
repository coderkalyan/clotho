// 18.14, 18.14.2: each thread has its own RNG: two threads that take turns
// draw what each would draw alone.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p, pa, pb;
  seq_t   alone_a, alone_b, a, b;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    p = process::self();
    p.srandom(11);
    alone_a = draw();
    p.srandom(22);
    alone_b = draw();
    fork
      begin
        pa = process::self();
        pa.srandom(11);
        for (int i = 0; i < 4; i++) begin
          #2;
          a[i] = $urandom;
        end
      end
      begin
        pb = process::self();
        pb.srandom(22);
        #1;
        for (int i = 0; i < 4; i++) begin
          #2;
          b[i] = $urandom;
        end
      end
    join
    $display("first thread: %b", a == alone_a);
    $display("second thread: %b", b == alone_b);
  end
endmodule
