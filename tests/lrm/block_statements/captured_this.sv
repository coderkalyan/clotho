// A process spawned by a method reaches the properties of the method's object,
// also after the method has returned.
module m;
  class C;
    int v;
    string n;
    function new(int v0, string n0);
      v = v0;
      n = n0;
    endfunction
    task run(int d);
      fork
        automatic int old = v;
        #d begin
          v = v + 100;
          $display("%0d %s: old=%0d v=%0d", $time, n, old, v);
        end
      join_none
      v = v + 1;
    endtask
  endclass
  C a = new(1, "a");
  C b = new(2, "b");
  initial begin
    a.run(1);
    b.run(2);
    #3 $display("objects: %0d %0d", a.v, b.v);
  end
endmodule
