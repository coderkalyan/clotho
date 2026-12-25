// 8.17: default expands to the superclass constructor's argument list, itself possibly
// expanded, between the arguments written before and after it.
module t;
  class Base;
    string name;
    local int m_id = 41;
    function new(string name, output int id);
      this.name = name;
      id = m_id;
    endfunction
  endclass

  class Before extends Base;
    int size;
    function new(int size, default);
      super.new(default);
      this.size = size;
    endfunction
  endclass

  class After extends Before;
    bit enable;
    function new(default, bit enable);
      super.new(default);
      this.enable = enable;
    endfunction
  endclass

  initial begin
    Before b;
    After a;
    int id;
    id = 0;
    b = new(5, "before", id);
    $display("%s size %0d id %0d", b.name, b.size, id);
    id = 0;
    a = new(6, "after", id, 1'b1);
    $display("%s size %0d id %0d enable %0d", a.name, a.size, id, a.enable);
  end
endmodule
