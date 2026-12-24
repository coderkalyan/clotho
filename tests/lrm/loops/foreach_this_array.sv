// 12.7: the array name may start with this, here to reach a hidden property.
module t;
  class holder;
    int items [2];

    function void visit(int items);
      foreach (this.items[i]) $display("%0d of %0d", i, items);
    endfunction
  endclass

  holder h;

  initial begin
    h = new;
    h.visit(9);
  end
endmodule
