// 9.7, 9.6.3, 4.9.4. This is a ruling, the clauses leave it open: a nonblocking update
// that a process has scheduled still happens after kill() or disable fork ends the process.
module t;
  process killed, killed_at_once;
  bit a = 0, b = 0, c = 0;

  initial begin
    fork
      begin
        killed = process::self();
        a <= #5 1;
        #100;
      end
      begin
        b <= #5 1;
        #100;
      end
      begin
        killed_at_once = process::self();
        c <= 1;
        killed_at_once.kill();
      end
    join_none
    #1 killed.kill();
    disable fork;
    #10;
    $display("update due after kill(): %0d", a);
    $display("update due after disable fork: %0d", b);
    $display("update due in the time step of kill(): %0d", c);
  end
endmodule
