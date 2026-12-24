// Variables declared outside the module are sampled like its own. At tick n each is
// sampled as n and was n - 1 a tick before; in the time step of the tick it changes to
// n + 1.
int unit_v;

package store;
  int v;
endpackage

class holder;
  static int v;
endclass

interface bus;
  int v;
endinterface

module child;
  int v;
endmodule

module top;
  bit clk;
  int n = 1;
  bus b();
  child c();
  bit [1:3] unit_ok, package_ok, class_ok, interface_ok, instance_ok;

  cover property (@(posedge clk) $sampled(unit_v) == n && $past(unit_v) == n - 1)
    unit_ok[n] = 1;
  cover property (@(posedge clk) $sampled(store::v) == n && $past(store::v) == n - 1)
    package_ok[n] = 1;
  cover property (@(posedge clk) $sampled(holder::v) == n && $past(holder::v) == n - 1)
    class_ok[n] = 1;
  cover property (@(posedge clk) $sampled(b.v) == n && $past(b.v) == n - 1)
    interface_ok[n] = 1;
  cover property (@(posedge clk) $sampled(c.v) == n && $past(c.v) == n - 1)
    instance_ok[n] = 1;

  task set_all(input int value);
    unit_v = value;
    store::v = value;
    holder::v = value;
    b.v = value;
    c.v = value;
  endtask

  initial begin
    set_all(1);
    repeat (3) begin
      #5 set_all(n + 1);
      clk = 1;
      #5 clk = 0;
      n = n + 1;
    end
    $display("compilation unit: holds at ticks %b", unit_ok);
    $display("package: holds at ticks %b", package_ok);
    $display("static property: holds at ticks %b", class_ok);
    $display("interface: holds at ticks %b", interface_ok);
    $display("other instance: holds at ticks %b", instance_ok);
  end
endmodule
