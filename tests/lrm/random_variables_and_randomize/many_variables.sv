// 18.4, 18.8: a class may declare any number of random variables, here 70, and
// each has its own mode, also when the object is reached through a handle. Each
// line lists the variables that kept their value in 20 calls, or those that
// changed when they are fewer. A correct simulator fails with probability below
// 1e-189.
class Many;
  rand int v0, v1, v2, v3, v4, v5, v6, v7, v8, v9;
  rand int v10, v11, v12, v13, v14, v15, v16, v17, v18, v19;
  rand int v20, v21, v22, v23, v24, v25, v26, v27, v28, v29;
  rand int v30, v31, v32, v33, v34, v35, v36, v37, v38, v39;
  rand int v40, v41, v42, v43, v44, v45, v46, v47, v48, v49;
  rand int v50, v51, v52, v53, v54, v55, v56, v57, v58, v59;
  rand int v60, v61, v62, v63, v64, v65, v66, v67, v68, v69;

  function bit [69:0][31:0] values();
    return {v69, v68, v67, v66, v65, v64, v63, v62, v61, v60,
            v59, v58, v57, v56, v55, v54, v53, v52, v51, v50,
            v49, v48, v47, v46, v45, v44, v43, v42, v41, v40,
            v39, v38, v37, v36, v35, v34, v33, v32, v31, v30,
            v29, v28, v27, v26, v25, v24, v23, v22, v21, v20,
            v19, v18, v17, v16, v15, v14, v13, v12, v11, v10,
            v9, v8, v7, v6, v5, v4, v3, v2, v1, v0};
  endfunction
endclass

class Holder;
  rand Many m;
endclass

module top;
  Many p = new;
  Holder h = new;

  function automatic string list(bit [69:0] set);
    string s;
    s = "";
    for (int i = 0; i < 70; i++)
      if (set[i]) s = {s, $sformatf(" v%0d", i)};
    return s;
  endfunction

  task phase(string tag, bit through_handle);
    bit [69:0][31:0] old_values, new_values;
    bit [69:0] changed;
    int ok;
    ok = 0;
    changed = 0;
    repeat (20) begin
      old_values = p.values();
      if (through_handle) ok += h.randomize();
      else ok += p.randomize();
      new_values = p.values();
      for (int i = 0; i < 70; i++)
        if (new_values[i] != old_values[i]) changed[i] = 1;
    end
    if ($countones(changed) > 35)
      $display("%s: ok=%0d kept:%s", tag, ok, list(~changed));
    else
      $display("%s: ok=%0d changed:%s", tag, ok, list(changed));
  endtask

  initial begin
    h.m = p;
    phase("initial", 0);
    p.v1.rand_mode(0);
    p.v63.rand_mode(0);
    p.v64.rand_mode(0);
    p.v69.rand_mode(0);
    $display("modes v0=%0d v1=%0d v5=%0d v63=%0d v64=%0d v65=%0d v69=%0d",
             p.v0.rand_mode(), p.v1.rand_mode(), p.v5.rand_mode(),
             p.v63.rand_mode(), p.v64.rand_mode(), p.v65.rand_mode(),
             p.v69.rand_mode());
    phase("four off", 0);
    phase("through a handle", 1);
    p.rand_mode(0);
    phase("object off", 0);
    p.v65.rand_mode(1);
    phase("v65 on", 0);
    p.rand_mode(1);
    phase("object on", 0);
  end
endmodule
