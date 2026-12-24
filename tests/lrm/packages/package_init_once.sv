// 26.2: a package variable is initialized once, before any initial procedure starts.
package p;
  function int start();
    $display("initializing");
    return 5;
  endfunction
  int value = start();
endpackage

module user;
  import p::*;
  initial value++;
endmodule

module top;
  user u1();
  user u2();
  initial begin
    $display("running");
    #1 $display("value %0d", p::value);
  end
endmodule
