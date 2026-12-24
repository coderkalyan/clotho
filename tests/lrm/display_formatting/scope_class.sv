// In a method %m names the class that declares the method that runs, after the
// path of the module that declares the class and before "::". The caller and
// the type of the handle do not matter.
module top;
  class Base;
    function void own();
      $display("inherited %m");
    endfunction
    virtual function void over();
      $display("virtual %m");
    endfunction
    static function void common();
      $display("static %m");
    endfunction
    extern function void apart();
    function void run();
      begin : NB
        $display("block %m");
      end
    endfunction
  endclass
  function void Base::apart();
    $display("extern %m");
  endfunction
  class Derived extends Base;
    virtual function void over();
      $display("virtual %m");
    endfunction
  endclass
  initial begin : caller
    Base b;
    Derived d;
    d = new;
    b = d;
    d.own();
    b.over();
    Base::common();
    b.apart();
    b.run();
  end
endmodule
