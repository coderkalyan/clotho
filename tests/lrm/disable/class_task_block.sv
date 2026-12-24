// disable goes by the static block, not by the object: a block in a class task ends
// in the executions for all objects (9.6.2, 9.6.3, 13.3.1).
module top;
  class C;
    int id;

    function new(int id);
      this.id = id;
    endfunction

    task run(int d, bit quit);
      begin : blk
        #d;
        if (quit)
          disable blk;
        $display("object %0d rest of blk", id);
      end
      #id $display("object %0d at %0d", id, $time);
    endtask
  endclass

  C c1 = new(1);
  C c2 = new(2);

  initial
    c1.run(5, 1);

  initial
    c2.run(10, 0);
endmodule
