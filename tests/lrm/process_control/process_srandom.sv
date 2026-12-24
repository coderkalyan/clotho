// 9.7, 18.13.3: srandom() seeds the generator of the given process, not the caller's.
module t;
  process me, p, q;
  int unsigned from_p[2], from_q[2], mine[2];

  initial begin
    me = process::self();
    fork
      begin
        p = process::self();
        #2;
        from_p[0] = $urandom;
        from_p[1] = $urandom;
      end
    join_none
    #1;
    me.srandom(7);
    mine[0] = $urandom;
    me.srandom(7);
    p.srandom(100);
    mine[1] = $urandom;
    #2;
    fork
      begin
        q = process::self();
        q.srandom(100);
        from_q[0] = $urandom;
        from_q[1] = $urandom;
      end
    join
    $display("same seed, same values: %0d",
             from_p[0] == from_q[0] && from_p[1] == from_q[1]);
    $display("caller undisturbed: %0d", mine[0] == mine[1]);
  end
endmodule
