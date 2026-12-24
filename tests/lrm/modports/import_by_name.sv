// 25.7.2: a modport imports subroutines of the interface by name, before their
// declaration. They run in the interface instance that is connected, on items
// the modport does not list.
interface bus;
  int total = 5;
  modport mp (import add, current);
  task add(input int by, output int was);
    was = total;
    #3 total = total + by;
  endtask
  function int current();
    return total;
  endfunction
endinterface

module user (bus.mp p);
  int total = 100;
  int was, now;
  time done;
  initial begin
    #1 p.add(2, was);
    now = p.current();
    done = $time;
  end
endmodule

module top;
  bus x();
  bus y();
  user ux(.p(x));
  user uy(.p(y));
  initial begin
    y.total = 50;
    #10 $display("x: was=%0d now=%0d time=%0d", ux.was, ux.now, ux.done);
    $display("y: was=%0d now=%0d time=%0d", uy.was, uy.now, uy.done);
  end
endmodule
