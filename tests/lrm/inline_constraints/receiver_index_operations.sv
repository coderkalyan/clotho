// An index of the receiver written with this.k is the one written with k, in every form of the
// index, so that local:: with it names the object's variable. With another variable, j, it names
// state, also of the same form (18.7.1).
module t;
  class C;
    rand bit [7:0] x;
  endclass

  typedef struct { int slot[4]; } S;

  class H;
    bit [1:0] k = 1, j = 2;
    int idx[4] = '{0, 1, 2, 3};
    S s = '{'{0, 1, 2, 3}};
    C ba[4];
    function void run();
      C one, two;
      int same;
      foreach (ba[i]) ba[i] = new;
      // system call
      one = ba[$unsigned(k)];
      one.x = 0;
      void'(ba[$unsigned(this.k)].randomize() with { x == 5; });
      void'(ba[$unsigned(this.k)].randomize() with { local::ba[$unsigned(k)].x == 9; });
      same = one.x;
      two = ba[$unsigned(j)];
      two.x = 7;
      void'(ba[$unsigned(this.k)].randomize() with { x == local::ba[$unsigned(j)].x; });
      $display("system_call %0d %0d", same, one.x);
      // concatenation
      one = ba[{1'b0, k}];
      one.x = 0;
      void'(ba[{1'b0, this.k}].randomize() with { x == 5; });
      void'(ba[{1'b0, this.k}].randomize() with { local::ba[{1'b0, k}].x == 9; });
      same = one.x;
      two = ba[{1'b0, j}];
      two.x = 7;
      void'(ba[{1'b0, this.k}].randomize() with { x == local::ba[{1'b0, j}].x; });
      $display("concatenation %0d %0d", same, one.x);
      // replication
      one = ba[{1{k}}];
      one.x = 0;
      void'(ba[{1{this.k}}].randomize() with { x == 5; });
      void'(ba[{1{this.k}}].randomize() with { local::ba[{1{k}}].x == 9; });
      same = one.x;
      two = ba[{1{j}}];
      two.x = 7;
      void'(ba[{1{this.k}}].randomize() with { x == local::ba[{1{j}}].x; });
      $display("replication %0d %0d", same, one.x);
      // range select
      one = ba[k[1:0]];
      one.x = 0;
      void'(ba[this.k[1:0]].randomize() with { x == 5; });
      void'(ba[this.k[1:0]].randomize() with { local::ba[k[1:0]].x == 9; });
      same = one.x;
      two = ba[j[1:0]];
      two.x = 7;
      void'(ba[this.k[1:0]].randomize() with { x == local::ba[j[1:0]].x; });
      $display("range_select %0d %0d", same, one.x);
      // element select
      one = ba[{k, 1'b1}[1]];
      one.x = 0;
      void'(ba[{this.k, 1'b1}[1]].randomize() with { x == 5; });
      void'(ba[{this.k, 1'b1}[1]].randomize() with { local::ba[{k, 1'b1}[1]].x == 9; });
      same = one.x;
      two = ba[{j, 1'b1}[1]];
      two.x = 7;
      void'(ba[{this.k, 1'b1}[1]].randomize() with { x == local::ba[{j, 1'b1}[1]].x; });
      $display("element_select %0d %0d", same, one.x);
      // member access
      one = ba[s.slot[k]];
      one.x = 0;
      void'(ba[s.slot[this.k]].randomize() with { x == 5; });
      void'(ba[s.slot[this.k]].randomize() with { local::ba[s.slot[k]].x == 9; });
      same = one.x;
      two = ba[s.slot[j]];
      two.x = 7;
      void'(ba[s.slot[this.k]].randomize() with { x == local::ba[s.slot[j]].x; });
      $display("member_access %0d %0d", same, one.x);
      // conditional: a constraint reads no state through ?:
      one = ba[(k == 1 ? 2'd1 : 2'd2)];
      one.x = 0;
      void'(ba[(this.k == 1 ? 2'd1 : 2'd2)].randomize() with { x == 5; });
      void'(ba[(this.k == 1 ? 2'd1 : 2'd2)].randomize() with { local::ba[(k == 1 ? 2'd1 : 2'd2)].x == 9; });
      same = one.x;
      $display("conditional %0d", same);
      // nested
      one = ba[idx[$unsigned({k})]];
      one.x = 0;
      void'(ba[idx[$unsigned({this.k})]].randomize() with { x == 5; });
      void'(ba[idx[$unsigned({this.k})]].randomize() with { local::ba[idx[$unsigned({k})]].x == 9; });
      same = one.x;
      two = ba[idx[$unsigned({j})]];
      two.x = 7;
      void'(ba[idx[$unsigned({this.k})]].randomize() with { x == local::ba[idx[$unsigned({j})]].x; });
      $display("nested %0d %0d", same, one.x);
    endfunction
  endclass

  initial begin
    automatic H h = new;
    h.run();
  end
endmodule
