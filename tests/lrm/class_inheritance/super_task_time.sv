// 8.15, 8.20, 13.3: a task called through super may consume time; the override goes on
// after it returns, and virtual calls it makes after the delay are the object's.
module t;
  class Base;
    virtual function string name();
      return "base";
    endfunction
    virtual task run();
      #4;
      $display("%0d in base: %s", $time, name());
    endtask
  endclass

  class Derived extends Base;
    virtual function string name();
      return "derived";
    endfunction
    virtual task run();
      #1;
      $display("%0d before super", $time);
      super.run();
      $display("%0d after super", $time);
    endtask
  endclass

  initial begin
    Base b;
    Derived d;
    d = new;
    b = d;
    b.run();
    $display("%0d returned", $time);
  end
endmodule
