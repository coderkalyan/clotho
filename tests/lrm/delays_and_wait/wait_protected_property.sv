// 9.4.2, 9.4.3: a virtual task of a parameterized class can wait on protected
// properties that a virtual function writes.
`timescale 1ns/1ns
module top;
  class Node;
  endclass
  class Hidden #(type T = int);
    protected T q [$];
    protected Node owner = new;
    virtual task watch();
      fork
        wait (q.size() == 1) $display("queue %0d", $time);
        wait (owner == null) $display("handle %0d", $time);
      join
    endtask
    virtual function void push(T item);
      q.push_back(item);
    endfunction
    virtual function void release_owner();
      owner = null;
    endfunction
  endclass
  Hidden #(string) h = new;
  initial h.watch();
  initial begin
    #1 h.push("item");
    #1 h.release_owner();
  end
endmodule
