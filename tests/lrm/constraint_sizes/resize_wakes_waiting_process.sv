// Two processes wait for a size of 3 from time 0. The call at time 3 resizes both
// arrays, and the processes resume at that time.
module top;
  class C;
    rand bit [7:0] d[];
    rand bit [7:0] q[$];
    constraint c { d.size() == 3; q.size() == 3; }
  endclass

  C c;
  int ok;
  int resumed_d = -1, resumed_q = -1;

  initial begin
    c = new;
    fork
      begin
        wait (c.d.size() == 3);
        resumed_d = $time;
      end
      begin
        wait (c.q.size() == 3);
        resumed_q = $time;
      end
    join_none
    #3 ok = c.randomize();
    #5 $display("ok=%0d d resumed at %0d, q resumed at %0d", ok, resumed_d, resumed_q);
  end
endmodule
