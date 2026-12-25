// The class is declared in the interface, so its type differs between instances
// (6.22). While a process waits on the first property of the object in b, and after
// it, each handle reaches the other properties in the object of its own instance.
interface bus;
  class item;
    logic [7:0] n = 0;
    string s = "";
    logic [39:0] w = 0;
  endclass

  item o = new;
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;

  initial begin
    a.o.s = "a0";
    b.o.s = "b0";
    a.o.w = 40'h00_0000_0001;
    b.o.w = 40'h00_0000_0002;
    #1 a.o.n = 5;
    #1 a.o.n = 1;
    $display("read while waiting %s %h %s %h", w.o.s, w.o.w, v.o.s, v.o.w);
    w.o.s = "a1";
    v.o.s = "b1";
    w.o.w = 40'haa_0000_0001;
    v.o.w = 40'hbb_0000_0002;
    $display("written while waiting %s %h %s %h", a.o.s, a.o.w, b.o.s, b.o.w);
    #1 b.o.n = 5;
  end

  initial begin
    wait (b.o.n == 5);
    $display("woke %0d", $time);
    $display("read %s %h %s %h", w.o.s, w.o.w, v.o.s, v.o.w);
    w.o.s = "a2";
    v.o.s = "b2";
    w.o.w = 40'hcc_0000_0003;
    v.o.w = 40'hdd_0000_0004;
    $display("written %s %h %s %h", a.o.s, a.o.w, b.o.s, b.o.w);
    $display("waited on %h %h", a.o.n, b.o.n);
  end
endmodule
