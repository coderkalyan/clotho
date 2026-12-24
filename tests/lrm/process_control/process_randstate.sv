// 9.7, 18.13.4, 18.13.5: get_randstate() and set_randstate() act on the given process.
// A third process copies the generator state of p to q, and q then draws what p draws.
module t;
  process p, q;
  string saved;
  int unsigned from_p[2], from_q[2];

  initial begin
    p = process::self();
    #2;
    from_p[0] = $urandom;
    from_p[1] = $urandom;
  end

  initial begin
    q = process::self();
    #3;
    from_q[0] = $urandom;
    from_q[1] = $urandom;
  end

  initial begin
    #1;
    saved = p.get_randstate();
    q.set_randstate(saved);
    #4;
    $display("same state, same values: %0d",
             from_p[0] == from_q[0] && from_p[1] == from_q[1]);
  end
endmodule
