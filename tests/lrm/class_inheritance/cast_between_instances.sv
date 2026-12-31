// 6.22, 8.16: a class declared in a module is a type of its own in each instance.
package p;
  class Root; endclass
  Root made;
endpackage

module m(input bit make, look);
  class Packet extends p::Root; endclass
  Packet mine;
  always @(posedge make) begin
    mine = new;
    p::made = mine;
  end
  always @(posedge look) begin
    int ok;
    ok = $cast(mine, p::made);
    $display("%m %0d", ok);
  end
endmodule

module top;
  bit make, look_a, look_b;
  m a(make, look_a);
  m b(1'b0, look_b);
  initial begin
    #1 make = 1;
    #1 look_a = 1;
    #1 look_b = 1;
  end
endmodule
