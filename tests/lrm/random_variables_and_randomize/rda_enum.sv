// 18.3: an element of enum type is drawn from the named constants only, and
// each of them can be drawn. The constants leave holes in the base type.
module top;
  typedef enum bit [2:0] {RED = 1, GREEN = 4, BLUE = 6} color_e;

  class C;
    rand color_e d[];
    rand color_e q[$];
  endclass

  C p = new;
  int ok;
  bit red, green, blue;
  int outside;

  task tally(color_e c);
    case (c)
      RED:     red = 1;
      GREEN:   green = 1;
      BLUE:    blue = 1;
      default: outside++;
    endcase
  endtask

  task show(string name);
    $display("%s: red=%0d green=%0d blue=%0d outside=%0d", name, red, green,
             blue, outside);
    red = 0;
    green = 0;
    blue = 0;
    outside = 0;
  endtask

  initial begin
    p.d = new[200];
    repeat (200) p.q.push_back(RED);
    ok = p.randomize();
    $display("ok=%0d d=%0d q=%0d", ok, p.d.size(), p.q.size());
    foreach (p.d[i]) tally(p.d[i]);
    show("d");
    foreach (p.q[i]) tally(p.q[i]);
    show("q");
  end
endmodule
