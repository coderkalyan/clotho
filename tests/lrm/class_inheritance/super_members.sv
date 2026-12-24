// 8.15: super reads, writes and calls the overridden members of the base class.
module t;
  class Packet;
    int value;
    function int delay();
      return value * value;
    endfunction
  endclass

  class LinkedPacket extends Packet;
    int value;
    function void set();
      super.value = 3;
      value = 4;
    endfunction
    function int delay();
      return super.delay() + value * super.value;
    endfunction
    function int base_delay();
      return this.super.delay();
    endfunction
  endclass

  initial begin
    Packet p;
    LinkedPacket lp;
    lp = new;
    p = lp;
    lp.set();
    $display("values %0d %0d", p.value, lp.value);
    $display("delay %0d", lp.delay());
    $display("this.super %0d", lp.base_delay());
  end
endmodule
