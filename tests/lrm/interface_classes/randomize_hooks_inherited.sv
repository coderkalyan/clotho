interface class I1;
endclass

interface class I2;
endclass

interface class J extends I1, I2;
endclass

class Base;
  function void pre_randomize();
    $display("Base pre");
  endfunction
  function void post_randomize();
    $display("Base post");
  endfunction
endclass

class C extends Base implements J;
  rand int x;
endclass

module top;
  C c;
  J j;
  int ok;
  initial begin
    c = new;
    j = c;
    ok = j.randomize();
    $display("ok=%0d", ok);
  end
endmodule
