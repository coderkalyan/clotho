// 15.2, 8.14, 8.15: mailbox can be used as a base class, here with its parameter
// taken from the derived class. The derived put() and get() hide the originals
// and block in them through super. A handle of the base class reaches the
// originals, on the same queue.
module top;
  class slot #(type T = int) extends mailbox #(T);
    int placed, taken;

    function new();
      super.new(1);
    endfunction

    function bit is_full();
      return num() == 1;
    endfunction

    task put(T message);
      super.put(message);
      placed++;
    endtask

    task get(ref T message);
      super.get(message);
      taken++;
    endtask
  endclass

  slot #(string) m = new;
  mailbox #(string) base;
  string a = "one", b = "two", s;

  initial begin
    m.put(a);
    m.put(b);
  end

  initial begin
    #1 $display("second put blocked, placed: %0d", m.placed);
    $display("full: %0d", m.is_full());
    $display("try_put: %0d", m.try_put(a) > 0);

    base = m;
    #4 base.get(s);
    #1 $display("base get: %s, placed %0d, taken %0d", s, m.placed, m.taken);
    base.get(s);
    $display("base get: %s", s);
    base.put(a);
    $display("base put, placed %0d, num %0d", m.placed, m.num());

    m.get(s);
    $display("message waiting: %s, taken %0d", s, m.taken);
    m.get(s);
    $display("get waiting: %s, taken %0d", s, m.taken);
    $display("full: %0d", m.is_full());
  end

  initial #10 m.put(b);
endmodule
