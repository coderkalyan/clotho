// 26.2, 6.8: package variables of every storage kind are initialized and written from a module.
package p;
  typedef struct {
    int id;
    string tag;
  } item_t;
  real ratio = 1.5;
  string name = "ab";
  logic [99:0] wide = 1;
  int list[3] = '{1, 2, 3};
  int q[$] = '{4, 5};
  item_t item = '{7, "x"};
endpackage

module changer;
  import p::*;
  initial begin
    #1;
    ratio = ratio + 1.0;
    name = {name, "cd"};
    wide[99:96] = 4'hf;
    list[1] <= 20;
    q.push_back(6);
    item.id = 8;
  end
endmodule

module top;
  changer c();
  initial begin
    repeat (2) begin
      $display("%0d real %0.1f", $time, p::ratio);
      $display("%0d string %s", $time, p::name);
      $display("%0d wide %h", $time, p::wide);
      $display("%0d array %0d %0d %0d", $time, p::list[0], p::list[1], p::list[2]);
      $display("%0d queue %0d %0d", $time, p::q.size(), p::q[$]);
      $display("%0d struct %0d %s", $time, p::item.id, p::item.tag);
      #2;
    end
  end
endmodule
