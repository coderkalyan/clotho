// 9.4.2 with 25.9: an event on a signal of a virtual interface belongs to the
// instance that the object's virtual interface represents.
interface bus_if;
  logic grant = 0;
endinterface

class Agent;
  virtual bus_if bus;

  function new(virtual bus_if b);
    bus = b;
  endfunction

  task wait_for_bus();
    @(posedge bus.grant);
  endtask
endclass

module top;
  bus_if a();
  bus_if b();

  initial begin
    automatic Agent x = new(a);
    x.wait_for_bus();
    $display("a granted at %0d", $time);
  end

  initial begin
    automatic Agent y = new(b);
    y.wait_for_bus();
    $display("b granted at %0d", $time);
  end

  initial begin
    #1 b.grant = 1;
    #1 a.grant = 1;
  end
endmodule
