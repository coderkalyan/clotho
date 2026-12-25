// 18.4, 18.8: handles, randc variables and static variables declared after 66
// other random variables are randomized and have modes like any other. The class
// has one inactive and one active variable of each kind. A correct simulator
// fails with probability below 1e-150.
class Item;
  rand int v;
  int pre;
  function void pre_randomize();
    pre++;
  endfunction
endclass

class Many;
  rand int v0, v1, v2, v3, v4, v5, v6, v7, v8, v9;
  rand int v10, v11, v12, v13, v14, v15, v16, v17, v18, v19;
  rand int v20, v21, v22, v23, v24, v25, v26, v27, v28, v29;
  rand int v30, v31, v32, v33, v34, v35, v36, v37, v38, v39;
  rand int v40, v41, v42, v43, v44, v45, v46, v47, v48, v49;
  rand int v50, v51, v52, v53, v54, v55, v56, v57, v58, v59;
  rand int v60, v61, v62, v63, v64, v65;
  rand Item item_off = new;
  rand Item item_on = new;
  randc bit [3:0] cyclic_off, cyclic_on;
  static rand int static_off, static_on;

  function bit [65:0][31:0] values();
    return {v65, v64, v63, v62, v61, v60,
            v59, v58, v57, v56, v55, v54, v53, v52, v51, v50,
            v49, v48, v47, v46, v45, v44, v43, v42, v41, v40,
            v39, v38, v37, v36, v35, v34, v33, v32, v31, v30,
            v29, v28, v27, v26, v25, v24, v23, v22, v21, v20,
            v19, v18, v17, v16, v15, v14, v13, v12, v11, v10,
            v9, v8, v7, v6, v5, v4, v3, v2, v1, v0};
  endfunction
endclass

module top;
  Many p = new;
  bit [65:0][31:0] old_values, new_values;
  bit [65:0] changed;
  bit [15:0] seen;
  int ok, old_item, old_static;
  bit changed_item, changed_static;

  initial begin
    p.item_off.v = 7;
    p.cyclic_off = 5;
    Many::static_off = 9;
    p.item_off.rand_mode(0);
    p.cyclic_off.rand_mode(0);
    p.static_off.rand_mode(0);
    $display("modes item %0d %0d cyclic %0d %0d static %0d %0d",
             p.item_off.rand_mode(), p.item_on.rand_mode(),
             p.cyclic_off.rand_mode(), p.cyclic_on.rand_mode(),
             p.static_off.rand_mode(), p.static_on.rand_mode());
    repeat (16) begin
      old_values = p.values();
      old_item = p.item_on.v;
      old_static = Many::static_on;
      ok += p.randomize();
      new_values = p.values();
      for (int i = 0; i < 66; i++)
        if (new_values[i] != old_values[i]) changed[i] = 1;
      if (p.item_on.v != old_item) changed_item = 1;
      if (Many::static_on != old_static) changed_static = 1;
      seen[p.cyclic_on] = 1;
    end
    $display("ok=%0d others changed=%0d", ok, $countones(changed));
    $display("item off: v=%0d pre=%0d", p.item_off.v, p.item_off.pre);
    $display("item on: changed=%0d pre=%0d", changed_item, p.item_on.pre);
    $display("cyclic off: %0d", p.cyclic_off);
    $display("cyclic on: seen=%h", seen);
    $display("static off: %0d", Many::static_off);
    $display("static on: changed=%0d", changed_static);
  end
endmodule
