// A $strobe in a method reads its own object at the end of the step, also when no handle refers to it.
// A $strobe of p.x reads the object that p refers to at the end of the step.
module top;
  class item;
    int x;

    function void show();
      $strobe("method x=%0d", x);
    endfunction
  endclass

  item p, q, r;

  initial begin
    p = new;
    q = new;
    r = new;
    q.x = 3;
    r.x = 4;
    p.x = 1;
    p.show();
    p.x = 2;
    p = q;
    #10 $strobe("handle x=%0d", p.x);
    p = r;
    #10 $finish;
  end
endmodule
