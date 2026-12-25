// 7.5.1, 6.21: a static dynamic array in a function keeps its size and elements between
// calls; concurrent calls of an automatic task each have an array of their own.
module test;
  function void grow(int n);
    int t[];
    t = new[n](t);
    t[n - 1] = n;
    $display("static %0d: %0d %0d", t.size(), t[1], t[n - 1]);
  endfunction

  task automatic hold(int n);
    int t[];
    t = new[n];
    t[0] = n;
    #n;
    $display("automatic %0d: %0d at %0d", t.size(), t[0], $time);
  endtask

  initial begin
    grow(2);
    grow(4);
    fork
      hold(2);
      hold(3);
    join
  end
endmodule
