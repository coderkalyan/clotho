// `disable soft x` discards every weaker soft constraint in which `x` appears, also where the
// value of the expression does not depend on `x`, as in an arm that a constant condition does
// not take (18.5.13.2).
module t;
  class C #(int P = 1);
    rand bit [3:0] x, y; bit k = 1;
    int which; bit [7:0] z;
    constraint c {
      if (which==0) soft y == (P ? 4'd1 : x);
      if (which==1) soft y == (k ? 4'd1 : x);
      if (which==2) soft y == (k ? 4'd1 : 4'(x+1));
      if (which==3) soft P ? y == 1 : x == 2;
      if (which==4) soft y == 1 && (P ? 1 : x == 2);
      if (which==5) soft P -> y == 1 + 0*x;
      if (which==6) soft (!P && x == 1) || y == 1;
      if (which==7) soft y == 1 || (P==0 && x == 1);
      if (which==8) soft y == {4'(x*0), 4'd1};
      if (which==9) soft {x,3'b0,y==1} == {x,4'b1};
      if (which==10) soft y inside {1, (P ? 4'd1 : x)};
      if (which==11) soft y dist {(P ? 4'd1 : x) := 1};
      if (which==12) soft y == (x == x ? 4'd1 : 4'd2);
      if (which==13) soft y == 4'({x, 4'd1});
      if (which==14) soft y == 1 + (x < 0);
      if (which==15) soft y == 4'd1 + (x > 15);
      if (which==16) soft y == x ** 0;
      disable soft x;
    }
  endclass
  initial begin automatic C#() c = new; automatic int bad;
    for (int w=0; w<17; w++) begin c.which = w; bad=0;
      repeat (100) begin if (!c.randomize()) $display("fail"); if (c.y != 1) bad++; end
      $display("%0d: %s", w, bad!=0 ? "discarded" : "KEPT");
    end
  end
endmodule
