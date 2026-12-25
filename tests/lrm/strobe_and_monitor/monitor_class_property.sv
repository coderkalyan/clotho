// p.x changes when the property is written and when p refers to another object.
module top;
  class item;
    int x;
  endclass

  item p, q;

  initial begin
    p = new;
    q = new;
    q.x = 3;
    $monitor("%0d: x=%0d", $time, p.x);
    p.x = 1;
    #10 p.x = 2;
    #10 p = q;
    #10 q.x = 4;
    #10 $finish;
  end
endmodule
