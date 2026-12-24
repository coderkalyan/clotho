interface class I;
  pure virtual task run(input int d, input string tag, output int r);
endclass

class A implements I;
  int hits;
  virtual task run(input int d, input string tag, output int r);
    #d;
    hits++;
    $display("%0d A %s", $time, tag);
    r = d * 10;
  endtask
endclass

class B implements I;
  virtual task run(input int d, input string tag, output int r);
    #d;
    $display("%0d B %s", $time, tag);
    r = d * 100;
  endtask
endclass

module top;
  A a;
  B b;
  I i;
  int r1, r2;

  task automatic spawn(I obj, int d);
    I h;
    h = obj;
    fork
      begin
        int r;
        h.run(d, "spawned", r);
        $display("%0d r=%0d", $time, r);
      end
    join_none
  endtask

  initial begin
    a = new;
    b = new;
    i = a;
    spawn(a, 3);
    spawn(b, 1);
    fork
      i.run(4, "slow", r1);
      i.run(2, "fast", r2);
      #1 i = b;
    join
    $display("r1=%0d r2=%0d hits=%0d", r1, r2, a.hits);
  end
endmodule
