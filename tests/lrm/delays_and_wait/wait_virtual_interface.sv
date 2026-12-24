// 9.4.2, 9.4.3, 25.9: a condition can read a variable or a container of an interface
// through a virtual interface. Only a write to the instance the handle refers to
// counts, by whatever path: the instance, a handle or a task. The writes at 1, 4 and
// 7 release nothing.
`timescale 1ns/1ns
interface Bus;
  logic a = 0;
  int aa [int];
  string s = "no";
  int list [$];
  int items [$];
  int q [$] = {0};
  task put();
    items.push_back(1);
  endtask
  modport side (input items, import put);
endinterface

module top;
  class Holder;
    virtual Bus v;
  endclass
  Bus b1 ();
  Bus b2 ();
  virtual Bus handle;
  virtual Bus handles [2];
  virtual Bus.side restricted;
  Holder holder = new, late = new;

  initial begin
    handle = b1;
    handles[0] = b1;
    handles[1] = b2;
    restricted = b1;
    holder.v = b2;
    fork
      wait (handle.a) $display("module handle %0d", $time);
      wait (holder.v.aa.num() == 1) $display("property %0d", $time);
      wait (handles[1].list.size() == 1) $display("array element %0d", $time);
      wait (restricted.items.size() == 1) $display("modport handle %0d", $time);
      wait (handle.q.size() == 2) $display("queue %0d", $time);
      wait (late.v != null) $display("bound %0d", $time);
      wait (holder.v.s == "go") $display("string %0d", $time);
    join_none
    #1 b2.a = 1;
    #1 b1.a = 1;
    #1 holder.v.aa[7] = 1;
    #1 handles[0].list.push_back(1);
    #1 b2.list.push_back(1);
    #1 restricted.put();
    #1 begin
      void'(handle.q.pop_front());
      handle.q.push_back(0);
    end
    #1 handle.q.push_back(0);
    #1 late.v = b1;
    #1 holder.v.s = "go";
  end
endmodule
