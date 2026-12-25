// 25.7.1, 13.3.1, 6.21: a static local of an automatic interface task is initialized once
// in each interface instance and keeps its value between calls through a port.
interface bus;
  int last;

  task automatic put(input int v);
    static int n = 100;
    n++;
    last = v + n;
  endtask

  function int get();
    return last;
  endfunction
endinterface

module driver(bus b, input var int k);
  initial begin
    #1;
    #(k);
    b.put(10 * k);
    b.put(20 * k);
    $display("%0d: %0d %0d", k, b.last, b.get());
  end
endmodule

module top;
  bus b0();
  bus b1();
  driver d0(.b(b0), .k(1));
  driver d1(.b(b1), .k(2));
endmodule
