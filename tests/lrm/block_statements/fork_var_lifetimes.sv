// One process of the fork writes its variables and a sibling reads them, with
// two entries overlapping and a third later. The static variable is common to
// all entries. The others are new on each entry and initialized once for it.
module m;
  int calls;
  function int count();
    calls++;
    return calls;
  endfunction
  task automatic t(int d);
    fork
      // 6.21, 9.3.2, by ruling: a static variable of a fork is initialized once,
      // at the beginning of simulation, and not on each entry.
      static int st = 100;
      automatic int a = count();
      // 10.5, by ruling: initializers run in declaration order, so b sees a.
      automatic int b = a + 10;
      int c;
      #d begin
        st++;
        a++;
        c++;
      end
      #(d + 1) begin
        $display("%0d static: %0d", $time, st);
        $display("%0d initialized: %0d", $time, a);
        $display("%0d initialized from another: %0d", $time, b);
        $display("%0d uninitialized: %0d", $time, c);
      end
    join
  endtask
  initial begin
    fork
      t(2);
      #1 t(4);
    join
    t(1);
    $display("initializer calls: %0d", calls);
  end
endmodule
