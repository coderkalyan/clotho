// await() returns when the awaited process is ended by a disable, and the status of
// that process is then KILLED (9.7).
module top;
  process c;

  initial begin : p
    begin : blk
      fork
        begin
          c = process::self();
          #100;
        end
      join
    end
  end

  initial begin
    #1 c.await();
    $display("await returned at %0d", $time);
    if (c.status() == process::KILLED)
      $display("killed");
    else
      $display("not killed");
  end

  initial
    #5 disable p.blk;
endmodule
