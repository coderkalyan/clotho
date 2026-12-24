// 9.6.3: disable fork ends all descendants: children of every earlier fork, whichever
// subroutine spawned them, and grandchildren, also those of a terminated child.
// 15.3.3: the child ended in get() does not take a key returned later.
module t;
  semaphore sem;

  function void spawn_in_function();
    fork
      #10 $display("child of a function ran");
    join_none
  endfunction

  initial begin
    sem = new(0);
    fork
      #10 $display("child of the first fork ran");
      begin
        sem.get(1);
        $display("child blocked in get() ran");
      end
    join_none
    spawn_in_function();
    fork
      begin
        fork
          #10 $display("grandchild of a live child ran");
        join_none
        #10 $display("child of the last fork ran");
      end
      fork
        #10 $display("grandchild of a terminated child ran");
      join_none
    join_any
    #1 disable fork;
    sem.put(1);
    #1 $display("key still there: %0d", sem.try_get(1) > 0);
    #20 $display("done");
  end
endmodule
